// SPDX-License-Identifier: Apache-2.0
int bounded_quotient(int divisor) {
    if (divisor > 0) return 84 / divisor;
    return 0;
}
int main() {
    int owner = 7;
    {
        int& exclusive = owner;
        exclusive = 17;
        int observed = exclusive;
        if (observed != 17) return 1;
    }
    owner = bounded_quotient(2);
    {
        const int& left = owner;
        const int& right = owner;
        int observed = left;
        if (observed != 42) return 2;
        if (right != 42) return 3;
    }
    int count = 1;
    int shifted = 21 << count;
    if (shifted != 42) return 4;
    return owner;
}
