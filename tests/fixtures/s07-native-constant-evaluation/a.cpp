// SPDX-License-Identifier: Apache-2.0
// Separate real constant evaluation and closed-call witness.
namespace independent {
constexpr int identity(int value) {
    return value;
}
consteval int fixed() {
    return 10 + 1;
}
}
int auxiliary() {
    constexpr int first = independent::fixed();
    constexpr int second = independent::identity(first);
    int observed = independent::identity(second);
    if (first != 11) return 1;
    if (second != 11) return 2;
    if (observed != 11) return 3;
    return observed;
}
