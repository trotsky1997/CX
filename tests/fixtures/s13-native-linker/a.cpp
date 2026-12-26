// SPDX-License-Identifier: Apache-2.0
int linked_auxiliary(int input) {
    if (input == 7) return 11;
    return 17;
}
int auxiliary() {
    int first = linked_auxiliary(7);
    int second = linked_auxiliary(8);
    if (first != 11) return 1;
    if (second != 17) return 2;
    return first;
}
