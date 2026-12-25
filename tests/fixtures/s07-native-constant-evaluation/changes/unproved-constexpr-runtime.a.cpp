// SPDX-License-Identifier: Apache-2.0
constexpr int unsafe(int value) {
    return value + 1;
}
int auxiliary() {
    return unsafe(7);
}
