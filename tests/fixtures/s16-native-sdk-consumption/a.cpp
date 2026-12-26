// SPDX-License-Identifier: Apache-2.0
#include <cstdint>
#include <climits>
std::int32_t sdk_header_auxiliary(std::int32_t input, std::uint32_t selector) noexcept {
    if (selector == 7u) return input;
    return 17;
}
int auxiliary() {
    std::int32_t initial = 11;
    std::uint32_t selector = 7u;
    std::int32_t first = sdk_header_auxiliary(initial, selector);
    std::int32_t second = sdk_header_auxiliary(initial, 8u);
    if (INT_MAX != 2147483647) return 1;
    if (first != 11) return 2;
    if (second != 17) return 3;
    return first;
}
