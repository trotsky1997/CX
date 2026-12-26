#include <cstring>
#include <cstdint>
#include <cstddef>

int main() {
    char bytes[7] = {'a','b','c','d','e','f','\0'};
    void* (*volatile move_bytes)(void*, const void*, std::size_t) = &std::memmove;
    int (*volatile compare_bytes)(const char*, const char*) = &std::strcmp;
    move_bytes(bytes + 1, bytes, 5);
    if (compare_bytes(bytes, "aabcde") != 0) return 1;
    move_bytes(bytes, bytes + 1, 5);
    bytes[5] = '\0';
    if (compare_bytes(bytes, "abcde") != 0) return 2;
    if (sizeof(std::int32_t) != 4 || sizeof(std::size_t) != 8) return 3;
    return 42;
}
