// SPDX-License-Identifier: Apache-2.0
namespace main_case {
int pick(int value) {
    if (value == 1) return 42;
    if (value == 7) return 7;
    return 0;
}
int pick(unsigned int value) {
    if (value == 7u) return 11;
    return 0;
}
}
int main() {
    bool ready = true;
    int promoted = ready;
    unsigned int unsigned_value = 7;
    int signed_value = 7u;
    if (promoted != 1) return 1;
    if (unsigned_value != 7u) return 2;
    if (signed_value != 7) return 3;
    int selected = main_case::pick(ready);
    int unsigned_exact = main_case::pick(7u);
    int signed_exact = main_case::pick(7);
    if (selected != 42) return 4;
    if (unsigned_exact != 11) return 5;
    if (signed_exact != 7) return 6;
    return selected;
}
