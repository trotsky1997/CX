// SPDX-License-Identifier: Apache-2.0
int abi_bridge(int, int, int, int, int, int, int, int);
int main() {
    int first = abi_bridge(1, 2, 3, 4, 5, 6, 7, 42);
    int second = abi_bridge(1, 2, 3, 4, 5, 6, 17, 9);
    if (first != 42) return 1;
    if (second != 17) return 2;
    return first;
}
