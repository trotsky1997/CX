// SPDX-License-Identifier: Apache-2.0
// Compile-only negative: overlapping union lifetime is outside current proof.
union Pair { int first; int second; };
int auxiliary() {
    Pair value{1};
    return value.first;
}
