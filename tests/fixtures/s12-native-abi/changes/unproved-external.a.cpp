// SPDX-License-Identifier: Apache-2.0
int abi_primary(int, int, int, int, int, int, int, int);
int auxiliary() {
    return abi_primary(1, 2, 3, 4, 5, 6, 7, 11);
}
