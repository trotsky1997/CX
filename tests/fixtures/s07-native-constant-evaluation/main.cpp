// SPDX-License-Identifier: Apache-2.0
namespace primary {
constexpr int identity(int value) {
    return value;
}
consteval int fixed() {
    return 41 + 1;
}
}
int main() {
    constexpr int first = primary::fixed();
    constexpr int second = primary::identity(first);
    int observed = primary::identity(second);
    if (first != 42) return 1;
    if (second != 42) return 2;
    if (observed != 42) return 3;
    return observed;
}
