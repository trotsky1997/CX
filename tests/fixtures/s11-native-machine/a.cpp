// SPDX-License-Identifier: Apache-2.0
int machine_auxiliary(int input) {
    int value = 17;
    for (int i = 0; i < 3; ++i) {
        if (input == 7) {
            if (i == 2) value = 11;
        }
    }
    return value;
}
int auxiliary() {
    int first = machine_auxiliary(7);
    int second = machine_auxiliary(8);
    if (first != 11) return 1;
    if (second != 17) return 2;
    return first;
}
