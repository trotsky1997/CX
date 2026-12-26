// SPDX-License-Identifier: Apache-2.0
#include <cstddef>
#include <cstring>
#include <cstdint>
#include <climits>
int main() {
    if (sizeof(std::int32_t) != 4 || UINT32_MAX != 4294967295u || INT_MAX != 2147483647) return 4;
    char source[] = {'a', 'b', 'c', 'd', '4', '2', '\0'};
    char destination[8] = {};
    void* (*volatile move_bytes)(void*, const void*, std::size_t) = &std::memmove;
    int (*volatile compare_bytes)(const char*, const char*) = &std::strcmp;
    move_bytes(destination, source, 7);
    if (compare_bytes(destination, source) != 0) return 1;
    move_bytes(destination, destination + 4, 3);
    if (compare_bytes(destination, "42") != 0) return 2;
    if (destination[2] != '\0') return 3;
    return (destination[0] - '0') * 10 + (destination[1] - '0');
}
