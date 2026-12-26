// SPDX-License-Identifier: Apache-2.0
int select_count(bool choose) noexcept {
    if (choose) return 42;
    return 17;
}
int main() {
    int first = select_count(true);
    int second = select_count(false);
    if (first != 42) return 1;
    if (second != 17) return 2;
    return first;
}
