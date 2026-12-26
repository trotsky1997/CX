#include <cstdint>
#include <climits>

std::int32_t select_value(std::uint32_t selector, std::int32_t value) noexcept {
    if (selector == 9u) return value;
    return 17;
}
int main() {
    if (INT_MAX != 2147483647) return 1;
    if (select_value(9u, 42) != 42) return 2;
    if (select_value(8u, 42) != 17) return 3;
    return 42;
}
