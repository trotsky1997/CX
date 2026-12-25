// SPDX-License-Identifier: Apache-2.0
#include "local.hpp"
namespace dogfood {
int expected_exit() {
    int value = 41;
    value = S01_DOGFOOD_EXIT;
    return value;
}
}
int main() {
    return dogfood::expected_exit();
}
