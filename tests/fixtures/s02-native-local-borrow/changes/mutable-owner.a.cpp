// SPDX-License-Identifier: Apache-2.0
// Compile-only: mutating an owner while its supported shared lexical loan remains live.
int auxiliary() {
    int owner = 7;
    const int& ref = owner;
    owner = 8;
    return ref;
}
