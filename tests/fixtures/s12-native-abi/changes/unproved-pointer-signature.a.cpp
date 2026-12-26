// SPDX-License-Identifier: Apache-2.0
int inspect(const int* input) {
    return 11;
}
int auxiliary() {
    int value = 11;
    return inspect(&value);
}
