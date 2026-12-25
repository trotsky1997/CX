// SPDX-License-Identifier: Apache-2.0
#include <cx/test/runner_main.hpp>
#include <iostream>

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
