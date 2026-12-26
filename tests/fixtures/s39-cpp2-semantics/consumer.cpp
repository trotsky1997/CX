// SPDX-License-Identifier: Apache-2.0
int choose(int);
int main() {
    if (choose(7) != 42) { return 1; }
    if (choose(8) != 17) { return 2; }
    return 42;
}
