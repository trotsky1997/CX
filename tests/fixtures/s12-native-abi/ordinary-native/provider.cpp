// SPDX-License-Identifier: Apache-2.0
int abi_bridge(int a, int b, int c, int d, int e, int f, int g, int h) {
    if (a != 1) return 91;
    if (b != 2) return 92;
    if (c != 3) return 93;
    if (d != 4) return 94;
    if (e != 5) return 95;
    if (f != 6) return 96;
    if (g == 7) return h;
    return g;
}
