// SPDX-License-Identifier: Apache-2.0
int abi_aux(int a, int b, int c, int d, int e, int f, int g, int h) {
    if (a != 1) return 91;
    if (b != 2) return 92;
    if (c != 3) return 93;
    if (d != 4) return 94;
    if (e != 5) return 95;
    if (f != 6) return 96;
    if (g == 7) return h;
    return g;
}
unsigned int abi_aux_unsigned(unsigned int value, bool select) {
    if (select) return value;
    return 0u;
}
int auxiliary() {
    int first = abi_aux(1, 2, 3, 4, 5, 6, 7, 11);
    int second = abi_aux(1, 2, 3, 4, 5, 6, 17, 9);
    if (first != 11) return 1;
    if (second != 17) return 2;
    if (abi_aux_unsigned(19u, true) != 19u) return 3;
    if (abi_aux_unsigned(19u, false) != 0u) return 4;
    return first;
}
