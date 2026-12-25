// SPDX-License-Identifier: Apache-2.0
// Compile-only: equal-rank integral conversions, no unique overload winner.
int pick(int value) { return 1; }
int pick(unsigned int value) { return 2; }
int auxiliary() {
    return pick(7L);
}
