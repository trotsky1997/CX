// SPDX-License-Identifier: Apache-2.0
struct MainCell { int value; int tag; };
int main() {
    MainCell first{7, 13};
    MainCell second{8, 23};
    if (first.value != 7) return 1;
    if (first.tag != 13) return 2;
    if (second.value != 8) return 3;
    if (second.tag != 23) return 4;
    first.value = 42;
    second.tag = 17;
    if (first.tag != 13) return 5;
    if (second.value != 8) return 6;
    if (second.tag != 17) return 7;
    if (first.value != 42) return 8;
    return first.value;
}
