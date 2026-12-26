// SPDX-License-Identifier: Apache-2.0
#include "local.hpp"
LocalCount select_count(LocalCount value) noexcept {
    return value;
}
LocalCount select_count(bool enabled) noexcept {
    if (enabled) return 42;
    return 17;
}
int main() {
    const LocalCount owner = 42;
    const LocalCount& alias = owner;
    LocalCount first = select_count(alias);
    LocalCount second = select_count(false);
    if (first != 42) return 1;
    if (second != 17) return 2;
    return first;
}
