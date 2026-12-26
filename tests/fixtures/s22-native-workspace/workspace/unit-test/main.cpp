// SPDX-License-Identifier: Apache-2.0
int select_count(bool choose) noexcept {
    if (choose) return 42;
    return 17;
}
int main() {
    if (select_count(true) != 42) return 1;
    if (select_count(false) != 17) return 2;
    return 0;
}
