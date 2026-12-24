// SPDX-License-Identifier: Apache-2.0
#include "cx/test/short_macros.hpp"

CX_TEST("short-names", "explicit opt in") {
    int once = 0;
    CHECK(++once == 1);
    REQUIRE(once == 1);
}
int main() { return cx::test::run().exit_code(); }
