// SPDX-License-Identifier: Apache-2.0
#include <cstdint>
#include <climits>
std::int32_t sdk_header_auxiliary(std::uint32_t value) noexcept {
    if (value == UINT32_MAX) return 11;
    return 17;
}
int auxiliary() {
    std::uint32_t boundary = UINT32_MAX;
    std::int32_t first = sdk_header_auxiliary(boundary);
    std::int32_t second = sdk_header_auxiliary(7u);
    if (sizeof(std::int32_t) != 4) return 1;
    if (INT_MAX != 2147483647) return 2;
    if (first != 11) return 3;
    if (second != 17) return 4;
    return first;
}
