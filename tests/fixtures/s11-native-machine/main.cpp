// SPDX-License-Identifier: Apache-2.0
int machine_primary(int input) {
    int value = 17;
    for (int i = 0; i < 3; ++i) {
        if (input == 7) {
            if (i == 2) value = 42;
        }
    }
    return value;
}
int main() {
    int first = machine_primary(7);
    int second = machine_primary(8);
    if (first != 42) return 1;
    if (second != 17) return 2;
    return first;
}
