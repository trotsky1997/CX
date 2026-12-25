// SPDX-License-Identifier: Apache-2.0
// Compile-only negative: aggregate proof is outside the current scalar scope.
struct Pair { int first; int second; };
int auxiliary() {
    Pair value{1, 2};
    return value.first;
}
