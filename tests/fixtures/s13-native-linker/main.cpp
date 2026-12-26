// SPDX-License-Identifier: Apache-2.0
int linked_primary(int input) {
    if (input == 7) return 42;
    return 17;
}
int main() {
    int first = linked_primary(7);
    int second = linked_primary(8);
    if (first != 42) return 1;
    if (second != 17) return 2;
    return first;
}
